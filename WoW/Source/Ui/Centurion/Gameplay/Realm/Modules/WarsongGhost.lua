-- Private, visual-only drills on Eternity's PVPZone03. Coordinates are the
-- feet of the runner, measured on the collision mesh, in world yards.
local ghost = CenturionWarsongGhost
if not ghost or select(2, GetBuildInfo()) ~= "12343" then return end

-- Reconstructed practice lines, ordered by chapter time. These are modelled
-- footholds, not input recordings. Each point gives x, y, z and the speed
-- into it in yd/s. Negative speeds are ground approaches. A fifth field
-- marks a contact steeper than the client's ordinary landing limit.
local routes = {
    { time = 6, name = "Alliance tunnel / Front approach", key = "tot",
        {1391.000000, 1461.000000, 346.704277, 0},
        {1382.922206, 1461.000000, 343.040262, 7},
        {1372.137834, 1461.000000, 343.445030, 14},
        {1363.511940, 1461.000000, 344.685053, 14},
        {1357.922734, 1461.000000, 346.084880, 9.8},
    },
    { time = 35, name = "Alliance tunnel / Left roof transfer",
        {1386.500000, 1474.000000, 346.417515, 0, true},
        {1375.061240, 1474.000000, 333.661119, 7},
        {1374.761972, 1469.707103, 335.294645, 9.8},
        {1377.665612, 1468.955148, 336.932558, 7},
        {1375.073528, 1467.662357, 338.572952, 7},
        {1372.067730, 1466.073919, 340.161572, 7},
        {1368.724538, 1464.555653, 341.680672, 7},
        {1365.374363, 1463.258150, 343.222998, 7},
        {1364.434946, 1462.035560, 344.460676, 2.5},
    },
    { time = 75, name = "Alliance tunnel / Cliff to canopy",
        {1379.000000, 1437.500000, 342.333529, 0},
        {1375.158900, 1446.990695, 333.334625, 7},
        {1374.205705, 1452.638307, 334.880524, 11.2},
        {1377.187317, 1452.261202, 336.518167, 7},
        {1379.727616, 1453.778083, 338.157560, 7, true},
        {1375.427709, 1456.193816, 339.718318, 9.8},
        {1370.963851, 1457.990220, 341.299138, 9.8},
        {1365.439628, 1459.031184, 342.688837, 9.8},
        {1361.710085, 1460.164019, 344.128034, 7},
    },
    { time = 97, name = "Alliance tunnel / Outer corner",
        {1387.500000, 1453.250000, 346.733974, 0},
        {1377.549116, 1461.182315, 343.320897, 11.2},
        {1371.287313, 1459.543553, 342.430064, 7},
        {1362.784232, 1459.815207, 343.702657, 14},
        {1357.046018, 1459.998530, 345.052930, 9.8},
    },
    { time = 112, name = "Horde tunnel / Front spikes", key = "htot",
        {1095.000000, 1461.750000, 339.289589, 0},
        {1108.409219, 1461.825328, 334.988048, 11.2, true},
        {1109.802174, 1462.283125, 336.336071, 2.5},
        {1110.223889, 1459.505966, 333.097659, 2.5},
        {1110.336378, 1460.853721, 334.578599, 2.5},
        {1118.254092, 1462.456213, 330.913646, 7},
        {1116.536240, 1461.928825, 331.648529, 2.5, true},
    },
    { time = 144, name = "Horde tunnel / Side ridge",
        {1095.500000, 1450.500000, 339.216906, 0},
        {1102.579849, 1456.850577, 332.220214, 7},
        {1101.881508, 1454.904516, 332.202365, 2.5},
        {1110.334340, 1457.997457, 331.372513, 9.8},
    },
    { time = 170, name = "Alliance base / Ramp to banana", key = "banana",
        {1496.500000, 1383.250000, 355.576542, 0},
        {1500.241064, 1385.403937, 357.209340, 9.8},
        {1502.577965, 1387.447676, 358.840419, 7},
        {1503.604526, 1390.269580, 360.478179, 7},
        {1505.373813, 1392.672331, 362.116734, 7},
        {1507.526436, 1394.668125, 363.756680, 7},
        {1510.464255, 1394.812617, 365.396505, 7},
        {1510.866727, 1398.169826, 366.988785, 7},
        {1513.489126, 1399.601655, 368.627187, 7},
        {1513.097404, 1402.850078, 370.238392, 7},
        {1513.064261, 1409.366059, 371.263791, 9.8},
        {1513.009986, 1420.036636, 371.723977, 14},
    },
    { time = 203, name = "Alliance base / Ramp wall",
        {1497.250000, 1420.750000, 364.757027, 0, true},
        {1498.471821, 1420.460151, 366.319488, 2.5, true},
        {1499.856027, 1420.646675, 367.753473, 2.5},
        {1507.573968, 1426.883916, 368.546466, 14, true},
        {1508.798568, 1426.315690, 370.029809, 2.5},
        {1511.064821, 1429.588198, 371.434695, 7},
        {1513.017042, 1436.056466, 372.334803, 9.8},
    },
    { time = 222, name = "Alliance base / Tree approach",
        {1491.750000, 1375.250000, 354.611038, 0},
        {1495.580936, 1376.486604, 355.996158, 7},
        {1498.644727, 1378.944115, 357.423310, 7},
        {1502.203305, 1379.314006, 358.969734, 7},
        {1505.162511, 1379.761799, 360.607929, 7},
        {1507.747894, 1381.490726, 362.238513, 7},
        {1510.623844, 1381.988213, 363.878725, 7},
        {1514.775853, 1386.976852, 364.916800, 9.8},
        {1517.748728, 1388.424738, 366.522496, 7},
        {1516.793701, 1384.795934, 368.015414, 7},
        {1521.469810, 1389.242641, 369.071837, 9.8, true},
        {1522.417921, 1390.168650, 370.578573, 2.5},
        {1518.446948, 1392.768777, 372.169063, 9.8},
    },
    { time = 230, name = "Alliance base / Banana tree to wall",
        {1518.250000, 1393.500000, 372.835951, 0},
        {1522.103576, 1399.308420, 371.193555, 7},
        {1522.745970, 1404.040162, 372.132006, 7},
        {1523.729419, 1408.293649, 373.341862, 7},
        {1523.288748, 1410.630917, 372.180203, 2.5},
        {1524.983530, 1411.017576, 373.048455, 2.5},
        {1527.073812, 1416.763592, 372.638165, 7},
        {1533.866962, 1417.398090, 373.180835, 9.1},
        {1534.598518, 1419.078036, 373.830251, 2.5},
    },
    { time = 245, name = "Alliance base / Roof fake drop",
        {1538.000000, 1502.650000, 371.743000, 0},
        {1538.000000, 1504.450000, 371.743000, -7},
        {1538.000000, 1509.616000, 372.367000, 7},
        {1534.103000, 1504.687000, 371.740000, 7},
        {1537.753000, 1501.047000, 372.362000, 7},
    },
    { time = 253, name = "Alliance base / Roof corner return",
        {1540.250000, 1501.250000, 372.360293, 0},
        {1542.954942, 1506.905788, 371.748402, 7},
        {1537.848382, 1501.780064, 372.364325, 9.8},
    },
    { time = 260, name = "Horde base / Banana approach", key = "hbanana",
        {975.750000, 1544.000000, 362.307709, 0},
        {967.278911, 1548.659714, 363.201685, 14},
        {963.718786, 1551.136816, 364.428026, 7},
        {964.804171, 1554.973802, 365.829913, 7},
        {964.300819, 1556.524667, 366.915633, 2.5},
    },
    { time = 266, name = "Horde base / Ridge to channel",
        {960.750000, 1558.250000, 370.732167, 0},
        {960.978872, 1566.260505, 370.787830, 9.8},
        {958.039538, 1567.245651, 372.419289, 7},
        {962.275015, 1570.041534, 373.952408, 9.8},
        {968.552365, 1565.927093, 373.952408, 9.1},
    },
    { time = 294, name = "Horde base / Banana hillside",
        {942.500000, 1519.500000, 359.820361, 0},
        {943.997109, 1514.984741, 360.772251, 7},
        {946.939726, 1512.223185, 362.152908, 7},
        {951.200728, 1506.844255, 360.682401, 7},
        {949.609795, 1504.420164, 362.322781, 7},
        {944.720069, 1499.526715, 362.796437, 9.1},
        {943.018121, 1499.819453, 363.689352, 2.5},
        {941.105666, 1492.250042, 363.905501, 9.8},
    },
    { time = 314, name = "Horde base / Roof to spikes",
        {931.750000, 1466.250000, 367.603477, 0},
        {933.248094, 1474.195301, 367.601554, 9.8},
        {932.172635, 1476.163841, 366.974318, 2.5},
        {932.494199, 1482.468294, 366.304386, 7},
        {929.472477, 1487.904086, 365.758753, 7},
    },
    { time = 334, name = "Alliance fence / Outer posts", key = "fence",
        {1398.750000, 1386.000000, 340.962406, 0, true},
        {1398.922788, 1384.156866, 341.564533, 2.5, true},
        {1393.468235, 1377.729967, 341.271094, 9.8, true},
        {1387.762832, 1374.277183, 340.095780, 7},
    },
    { time = 341, name = "Alliance fence / Ridge to fence",
        {1411.250000, 1397.500000, 345.728060, 0},
        {1398.762142, 1385.776705, 341.023406, 14, true},
        {1393.380047, 1378.581690, 341.197766, 11.2},
        {1388.311155, 1374.264982, 340.038709, 7},
    },
    { time = 362, name = "Alliance fence / Tunnel-side posts",
        {1383.250000, 1404.250000, 342.885372, 0},
        {1375.783501, 1401.308652, 339.328766, 7},
        {1376.576887, 1388.512145, 335.795993, 11.2},
        {1370.916017, 1397.379964, 334.758092, 11.2},
    },
    { time = 374, name = "Horde fence / Tree-side rail", key = "hfence",
        {1049.000000, 1521.250000, 342.118497, 0},
        {1055.370894, 1521.674726, 343.207302, 9.8},
        {1055.058787, 1516.899446, 344.792121, 9.8},
        {1063.960367, 1514.012852, 344.705575, 11.2},
    },
    { time = 400, name = "Horde fence / Fence ridge",
        {1074.000000, 1511.000000, 340.791931, 0},
        {1075.286228, 1501.996407, 340.891683, 11.2},
        {1078.744369, 1496.156015, 341.774813, 9.8},
        {1079.019680, 1499.599911, 343.351691, 7},
        {1075.647293, 1497.399879, 344.736373, 7},
        {1076.073110, 1495.913348, 345.966941, 2.5},
        {1077.062960, 1489.598328, 345.188569, 7},
        {1075.203606, 1473.736889, 341.712453, 14},
    },
    { time = 423, name = "Horde fence / Ramp to fence",
        {1045.250000, 1515.750000, 338.787035, 0},
        {1049.675279, 1519.036044, 340.210290, 9.8},
        {1050.556175, 1520.293751, 341.457862, 2.5},
        {1054.888249, 1520.543568, 342.682968, 7},
        {1059.616571, 1519.237956, 343.521350, 7},
        {1061.763064, 1515.421294, 344.723514, 7},
    },
    { time = 434, name = "Alliance GY / Fake drop", key = "fake",
        {1410.750000, 1549.250000, 342.938638, 0},
        {1404.207973, 1547.243563, 341.498332, 7},
        {1402.260173, 1548.529555, 340.518358, 2.5},
        {1403.275174, 1546.732097, 340.511139, 2.5},
        {1406.342123, 1546.356947, 342.143436, 7},
        {1409.668032, 1549.818315, 343.063075, 7},
    },
    { time = 461, name = "Alliance GY / Uphill gap", key = "agy",
        {1398.179400, 1513.321600, 325.284000, 0},
        {1399.000000, 1513.100000, 325.909000, -2.5},
        {1400.457600, 1512.706500, 327.195600, 2.5},
        {1401.879500, 1513.204100, 328.487100, 2.5},
        {1403.460000, 1512.888000, 329.606800, 2.5},
        {1403.617800, 1511.310000, 330.772000, 2.5},
        {1403.617800, 1509.847500, 332.125100, 2.5},
        {1403.980000, 1508.600000, 333.508000, -2.5},
        {1400.056370, 1508.212740, 335.144210, 9.1},
        {1400.393920, 1506.862500, 336.583720, 2.5},
        {1400.463020, 1505.480500, 338.032100, 2.5},
        {1399.654050, 1504.324810, 339.450010, 2.5},
        {1398.609230, 1503.436720, 340.911730, 2.5},
        {1397.655040, 1502.482530, 342.395640, 2.5},
        {1398.388890, 1501.097910, 343.592540, 2.5},
        {1399.552390, 1500.190380, 344.927890, 2.5},
        {1401.167340, 1499.673590, 345.886570, 2.5},
    },
    { time = 470, name = "Alliance GY / Gap only", key = "agy2",
        {1403.617800, 1509.847500, 332.125100, 0},
        {1403.980000, 1508.600000, 333.508000, -2.5},
        {1400.056370, 1508.212740, 335.144210, 9.1},
        {1400.393920, 1506.862500, 336.583720, 2.5},
        {1400.463020, 1505.480500, 338.032100, 2.5},
        {1399.654050, 1504.324810, 339.450010, 2.5},
        {1398.609230, 1503.436720, 340.911730, 2.5},
        {1397.655040, 1502.482530, 342.395640, 2.5},
        {1398.388890, 1501.097910, 343.592540, 2.5},
        {1399.552390, 1500.190380, 344.927890, 2.5},
        {1401.167340, 1499.673590, 345.886570, 2.5},
    },
    { time = 472, name = "Alliance GY / Wide traverse", key = "wide",
        {1397.750000, 1512.750000, 325.152304, 0},
        {1399.994936, 1516.211690, 326.490465, 7},
        {1401.346279, 1513.319778, 328.112529, 7},
        {1402.818804, 1513.675018, 329.391741, 2.5},
        {1403.040581, 1510.640241, 331.027356, 7},
        {1403.755357, 1509.510645, 332.523487, 2.5},
        {1391.172506, 1508.301894, 331.843103, 14},
        {1390.206582, 1507.103597, 333.085022, 2.5},
        {1387.901030, 1505.266634, 334.724699, 7},
        {1388.240876, 1503.964166, 336.211892, 2.5},
        {1389.664774, 1504.101252, 337.606002, 2.5},
        {1391.055773, 1503.942748, 339.036263, 2.5},
        {1392.631808, 1503.931212, 340.218126, 2.5},
        {1399.055555, 1505.009324, 339.269223, 7},
        {1398.125646, 1503.979086, 340.713098, 2.5},
        {1397.264106, 1502.952443, 342.205912, 2.5},
        {1397.440025, 1499.979676, 343.844687, 7},
        {1400.332670, 1499.909665, 345.485091, 7},
    },
    { time = 475, name = "Alliance GY / Fence approach", key = "afence",
        {1402.000000, 1497.250000, 346.877910, 0},
        {1406.300635, 1498.796693, 347.960390, 7},
        {1411.401814, 1506.051144, 347.260762, 9.8},
        {1412.013625, 1500.884951, 348.765840, 9.8},
    },
    { time = 491, name = "Alliance GY / Fence to tunnel", key = "agyt",
        {1407.250000, 1497.000000, 357.844295, 0},
        {1404.390187, 1489.918558, 355.042684, 7},
        {1402.023824, 1485.395225, 355.714560, 7},
        {1395.686166, 1475.510520, 355.601940, 14},
        {1385.477788, 1464.514646, 345.172627, 9.8},
        {1375.903017, 1461.975387, 343.359167, 9.8},
        {1370.246193, 1461.998973, 343.489063, 7},
    },
    { time = 507, name = "Alliance GY / Deep climb", key = "deep",
        {1401.500000, 1612.500000, 325.251918, 0, true},
        {1401.727926, 1610.351472, 324.923110, 2.5, true},
        {1403.539934, 1604.556581, 324.566875, 7},
        {1404.778808, 1602.909173, 324.569167, 2.5},
        {1411.127899, 1599.951207, 325.327931, 9.8},
        {1414.182203, 1599.759656, 326.962414, 7},
        {1412.146165, 1602.559153, 328.537782, 7},
        {1412.134511, 1603.980923, 329.942458, 2.5},
        {1411.725492, 1605.025643, 331.570105, 2.5, true},
        {1410.787648, 1605.951461, 333.083533, 2.5, true},
        {1411.658312, 1606.907768, 334.617769, 2.5, true},
        {1408.828759, 1608.600097, 336.225049, 7},
        {1412.228937, 1609.851136, 337.758754, 7},
        {1412.421577, 1614.323160, 338.901884, 7},
        {1413.091164, 1613.083459, 340.321801, 2.5, true},
        {1414.163445, 1613.209813, 341.958551, 2.5, true},
        {1415.231248, 1613.273933, 343.596647, 2.5, true},
        {1416.267539, 1613.210233, 345.236978, 2.5, true},
        {1417.440368, 1613.199483, 346.846319, 2.5},
        {1419.099018, 1616.113364, 348.443963, 7},
    },
    { time = 522, name = "Horde GY / Log approach", key = "timber",
        {1063.250000, 1313.500000, 328.000973, 0},
        {1054.084117, 1310.031828, 328.843502, 14},
        {1047.523240, 1308.150073, 329.705532, 9.8},
    },
    { time = 540, name = "Horde GY / Log to bush shelf", key = "hgy",
        {1046.500000, 1308.400000, 329.814398, 0},
        {1041.456664, 1304.214031, 330.820297, 9.8, true},
        {1040.475100, 1305.223600, 332.241300, 2.5, true},
        {1039.524800, 1304.246100, 333.711200, 2.5, true},
        {1038.540300, 1305.258700, 335.127200, 2.5, true},
        {1037.591500, 1304.282900, 336.599400, 2.5, true},
        {1035.565000, 1304.282900, 336.710400, 2.5},
    },
    { time = 546, name = "Horde GY / Fast transfer", key = "fast",
        {1046.250000, 1308.400000, 329.840499, 0},
        {1041.176792, 1304.446271, 331.228140, 11.2, true},
        {1040.083036, 1304.525105, 332.861910, 2.5, true},
        {1039.037478, 1305.298790, 334.390068, 2.5, true},
        {1037.065074, 1308.327142, 335.926360, 7},
        {1035.345496, 1303.600428, 336.662735, 7},
    },
    { time = 553, name = "Horde GY / Machinery climb",
        {1049.068795, 1354.548749, 327.351136, 0},
        {1048.112426, 1359.175124, 328.326960, 7},
        {1044.489851, 1357.023857, 329.964411, 9.8, true},
        {1043.287462, 1357.205139, 331.552009, 2.5, true},
        {1042.060383, 1357.200631, 333.133073, 2.5, true},
        {1038.356432, 1354.864148, 334.334964, 7},
        {1036.873930, 1355.144487, 335.623071, 2.5},
        {1037.447293, 1356.382590, 337.091902, 2.5},
    },
    { time = 558, name = "Horde GY / Spike to rail", key = "rail",
        {1055.451000, 1400.205000, 338.740000, 0},
        {1056.400000, 1400.800000, 338.430000, -7},
        {1059.275000, 1402.603000, 340.020000, 7},
        {1062.860000, 1402.603000, 341.564000, 7},
        {1060.862000, 1407.043000, 342.431000, 7},
    },
    { time = 563, name = "Horde GY / Crossed logs",
        {1070.000000, 1333.000000, 330.994755, 0},
        {1071.758681, 1326.844615, 332.075689, 9.8},
        {1069.200197, 1317.667427, 330.693807, 9.8},
        {1066.611483, 1311.805480, 331.771697, 9.8},
    },
    { time = 572, name = "Horde GY / Upper beam",
        {1067.250000, 1316.750000, 330.461979, 0},
        {1068.509261, 1315.423015, 331.118652, 2.5},
        {1073.707196, 1320.534307, 332.645894, 14},
        {1074.898680, 1321.795609, 333.521215, 2.5},
        {1071.996335, 1328.007845, 332.059092, 7},
    },
    { time = 589, name = "Horde GY / Wagon to fence", key = "wagon",
        {1057.750000, 1426.800000, 338.894000, 0},
        {1057.750000, 1423.594000, 340.515000, 7},
        {1056.393000, 1420.201000, 342.042000, 7},
        {1057.050000, 1420.070000, 342.042000, -7},
        {1064.510000, 1416.041000, 342.538000, 11.2},
    },
    { time = 607, name = "Horde GY / Cart and timber",
        {1056.000000, 1420.000000, 342.041513, 0},
        {1055.981512, 1422.460151, 340.529436, 2.5},
        {1050.896367, 1418.189041, 339.395614, 7},
        {1049.686478, 1416.651517, 339.714143, 2.5},
        {1044.315381, 1417.457171, 340.080144, 7},
        {1047.775025, 1407.301799, 340.512314, 14},
    },
    { time = 627, name = "Midfield / Stump approach", key = "stump",
        {1200.250000, 1590.250000, 310.759529, 0},
        {1203.758338, 1597.806443, 312.078020, 14},
        {1205.327863, 1600.667734, 313.690494, 7},
        {1201.494803, 1603.373703, 314.689420, 7},
        {1204.841086, 1604.000537, 316.277070, 7},
        {1203.072867, 1597.254695, 317.491057, 11.2},
        {1203.261604, 1590.733476, 318.512531, 9.8},
    },
    { time = 639, name = "Midfield / Tree to stump",
        {1219.500000, 1616.000000, 333.772703, 0, true},
        {1209.195031, 1624.960843, 332.355327, 14},
        {1202.021612, 1625.265729, 330.367636, 7},
    },
    { time = 651, name = "Midfield / Outer bank to stump",
        {1210.750000, 1614.500000, 320.347054, 0},
        {1206.309610, 1603.749582, 316.201893, 9.8},
        {1203.174584, 1597.436973, 317.388479, 11.2},
        {1203.252866, 1591.104324, 318.501446, 9.8},
    },
    { time = 674, name = "Midfield / Side transfer",
        {1216.250000, 1617.250000, 329.381272, 0, true},
        {1210.380687, 1621.159079, 330.566471, 11.2},
        {1207.928037, 1624.085874, 332.035960, 7},
        {1206.266504, 1624.983725, 332.541268, 2.5},
        {1205.999821, 1627.001356, 332.625423, 2.5},
    },
    { time = 686, name = "Midfield / Rim and return",
        {1205.000000, 1624.750000, 332.502639, 0},
        {1208.955490, 1628.952708, 332.505091, 7},
        {1216.928869, 1618.819521, 328.879876, 11.2, true},
    },
    { time = 701, name = "Midfield / Tree pocket and wall",
        {1220.500000, 1613.750000, 336.805944, 0},
        {1223.344420, 1613.103244, 338.446176, 7},
        {1225.132770, 1616.232307, 339.985307, 7},
        {1227.820775, 1618.172022, 341.589655, 7},
    },
    { time = 723, name = "Midfield / Rock face above the stump",
        {1216.000000, 1597.000000, 332.640977, 0},
        {1220.224178, 1596.695356, 334.277622, 9.8},
        {1223.324739, 1597.120706, 335.906426, 7},
        {1222.679982, 1600.033817, 337.544992, 7},
        {1225.730693, 1601.710102, 339.115913, 7},
        {1229.209218, 1602.943451, 340.629099, 7},
        {1232.452712, 1601.478731, 342.180585, 7},
    },
    { time = 743, name = "Midfield / Upper ledges",
        {1254.250000, 1300.250000, 333.154909, 0},
        {1254.757223, 1293.941909, 334.270029, 9.8},
        {1257.148432, 1284.408206, 332.546388, 9.8},
        {1263.717627, 1275.050333, 332.610298, 14},
        {1267.433482, 1275.358867, 334.111191, 7},
    },
    { time = 764, name = "Midfield / Trunk to cliff",
        {1283.750000, 1281.000000, 329.941412, 0},
        {1285.105140, 1274.773191, 331.564165, 14},
        {1285.201114, 1273.471312, 333.088354, 2.5},
        {1287.639162, 1275.460072, 334.715506, 7},
        {1290.672858, 1272.484697, 335.990493, 7, true},
        {1290.256844, 1271.370991, 337.592435, 2.5, true},
        {1295.732270, 1270.966403, 338.881186, 9.1},
        {1296.200089, 1270.012395, 340.520062, 2.5, true},
        {1296.738771, 1269.091845, 342.158519, 2.5, true},
        {1296.023207, 1268.157762, 343.766179, 2.5, true},
    },
    { time = 787, name = "Midfield / Tree pocket",
        {1214.250000, 1621.250000, 327.027310, 0},
        {1217.446072, 1619.884211, 328.599454, 7, true},
        {1220.120112, 1621.410725, 330.232586, 7, true},
        {1221.287123, 1620.972461, 331.801258, 2.5, true},
        {1220.329987, 1617.640486, 333.375459, 7, true},
        {1218.375689, 1613.553808, 334.484385, 7, true},
        {1219.425252, 1612.785593, 336.012558, 2.5},
        {1222.347506, 1611.746803, 337.643902, 7},
        {1223.899743, 1615.281971, 339.097501, 7},
        {1225.125537, 1616.480895, 340.016608, 2.5},
    },
    { time = 805, name = "Midfield / High ridge return",
        {1229.250000, 1614.000000, 341.730643, 0},
        {1221.177322, 1606.171949, 336.833039, 9.1},
        {1216.810821, 1594.494053, 331.342860, 9.8},
    },
    { time = 825, name = "Midfield / Small cart", key = "cart",
        {1183.750000, 1298.750000, 316.107532, 0},
        {1184.098035, 1299.820862, 317.734012, 2.5},
        {1186.784231, 1294.510211, 319.008078, 9.8},
        {1187.858424, 1295.928163, 319.785219, 2.5},
        {1187.446187, 1290.002383, 319.590440, 7},
    },
    { time = 833, name = "Midfield / Axle and frame",
        {1160.750000, 1327.250000, 317.943372, 0},
        {1166.296426, 1332.704451, 318.815834, 11.2},
        {1165.690070, 1331.284931, 320.050711, 2.5},
        {1171.832348, 1334.458498, 318.499007, 7},
        {1169.108645, 1331.815005, 319.976824, 7},
    },
    { time = 846, name = "Midfield / Loaded cart",
        {1177.000000, 1331.000000, 326.367384, 0},
        {1174.759063, 1330.897761, 325.739739, 2.5},
        {1167.568096, 1339.649033, 325.862549, 14},
        {1170.524523, 1330.676042, 319.030009, 7},
        {1165.942000, 1334.042610, 319.127712, 7},
    },
    { time = 875, name = "Midfield / Low stumps", key = "mid",
        {1222.000000, 1450.000000, 320.123432, 0},
        {1227.757022, 1453.838015, 320.932196, 9.8},
        {1227.991755, 1441.435607, 317.911400, 11.2},
        {1216.332336, 1441.012072, 313.711610, 9.8},
    },
    { time = 901, name = "Midfield / Open stumps",
        {1167.500000, 1490.750000, 315.535956, 0},
        {1172.801963, 1494.579195, 314.548992, 7},
        {1181.380881, 1497.464410, 308.709380, 7},
        {1182.117581, 1495.307700, 307.945820, 2.5},
        {1179.423266, 1489.307705, 306.905325, 7},
    },
    { time = 920, name = "Midfield / Stump to roots",
        {1236.750000, 1572.000000, 319.379365, 0},
        {1244.102920, 1572.000000, 319.510113, 9.1},
        {1251.562102, 1568.281086, 315.307749, 7},
        {1250.913167, 1570.206164, 315.403249, 2.5},
        {1252.909001, 1570.149504, 315.604572, 2.5},
    },
    { time = 932, name = "Midfield / Root transfer", key = "roots",
        {1250.770935, 1570.127941, 315.353121, 0},
        {1257.310584, 1574.912161, 316.726526, 14},
        {1258.076610, 1577.240550, 315.254290, 2.5},
    },
    { time = 954, name = "Boundary / Alliance wall", key = "edge",
        {1412.750000, 1415.250000, 345.443635, 0},
        {1416.481170, 1418.712346, 346.128380, 7},
        {1418.400514, 1423.116363, 347.045153, 7},
        {1421.133232, 1427.150874, 348.616140, 9.8, true},
        {1424.315025, 1426.852304, 350.237757, 7},
        {1427.651606, 1425.185172, 351.738236, 7},
        {1427.356708, 1419.186566, 352.991098, 9.8},
        {1435.684616, 1423.046451, 354.060809, 14},
        {1435.276345, 1426.134132, 355.691007, 7, true},
        {1435.769976, 1427.363567, 357.198163, 2.5},
    },
    { time = 995, name = "Boundary / Alliance ledges",
        {1428.750000, 1418.250000, 353.114637, 0},
        {1435.352744, 1417.027634, 354.037212, 9.8},
        {1437.878459, 1418.647744, 355.675070, 7},
        {1440.640852, 1417.296400, 357.308492, 7},
        {1441.679945, 1412.621822, 358.236852, 7},
        {1443.054635, 1414.069805, 358.438275, 2.5},
    },
    { time = 1015, name = "Boundary / Horde hillside",
        {1013.750000, 1299.500000, 343.048007, 0},
        {1015.623537, 1293.346954, 344.114501, 9.8},
        {1022.212347, 1292.062944, 345.417767, 11.2},
        {1020.730520, 1288.574903, 346.897670, 7},
        {1019.411482, 1287.269570, 347.488321, 2.5},
    },
    { time = 1049, name = "Boundary / Horde channel",
        {961.250000, 1557.500000, 370.305247, 0},
        {960.012622, 1561.146064, 371.762901, 7},
        {958.940449, 1566.476155, 372.123213, 7},
        {957.588614, 1565.457595, 373.088061, 2.5},
        {963.364212, 1569.086920, 373.952408, 9.8},
    },
    { time = 1072, name = "Boundary / Channel supports",
        {964.250000, 1571.250000, 373.952408, 0},
        {969.166162, 1564.833991, 373.952408, 9.8},
        {974.082325, 1558.417983, 373.952408, 9.8},
        {978.345936, 1551.551001, 373.952408, 9.8},
        {981.361007, 1544.051456, 373.952408, 9.8},
        {984.806803, 1535.480548, 373.952408, 11.2},
    },
    { time = 1090, name = "Boundary / Channel return",
        {986.000000, 1534.000000, 373.952408, 0},
        {988.003925, 1524.982337, 373.952408, 11.2},
        {989.757360, 1517.091881, 373.952408, 9.8},
        {991.235572, 1509.145265, 373.952408, 9.8},
        {993.254722, 1505.722532, 375.360162, 7},
        {992.096144, 1492.128124, 373.952408, 14},
    },
    { time = 1115, name = "Boundary / Alliance roof cliff",
        {1547.750000, 1524.000000, 380.227316, 0},
        {1542.769898, 1522.414555, 380.790218, 7},
        {1540.376472, 1522.156625, 379.507342, 2.5},
        {1537.599485, 1520.942342, 374.975354, 2.5, true},
    },
    { time = 1140, name = "Boundary / Horde ridge",
        {922.750000, 1368.750000, 386.571941, 0},
        {921.333291, 1368.561761, 387.967677, 2.5},
        {920.975116, 1367.020322, 389.138662, 2.5},
        {919.939698, 1366.547265, 390.761280, 2.5, true},
        {918.826699, 1365.834627, 392.271354, 2.5, true},
        {917.734210, 1365.091841, 393.781889, 2.5, true},
        {916.812245, 1365.988997, 395.321597, 2.5, true},
    },
    { time = 1175, name = "Boundary / Outer tree wall",
        {1216.500000, 1615.500000, 331.000766, 0, true},
        {1219.218025, 1617.094665, 332.627404, 7, true},
        {1218.398478, 1613.906002, 334.235443, 7, true},
        {1219.102617, 1612.956109, 335.840466, 2.5},
        {1222.465120, 1609.966328, 337.459811, 9.8},
        {1224.695739, 1611.916510, 339.099082, 7},
        {1228.099380, 1608.152795, 340.632321, 9.8},
        {1233.129307, 1605.465225, 341.995500, 9.8},
    },
}

-- Precompute one playback timeline per line. The horizontal speed sets
-- flight time even for contacts close to the apex. Interpolate the small
-- rounding residual at the ends so that a landing never snaps.
local gravity = 19.291105
local stand, run, takeoff, air, fall, land, walk = 1, 2, 3, 4, 5, 6, 7
local function heading(a, b)
    return math.atan2(b[2]-a[2], b[1]-a[1])
end
local function lerp(a, b, t) return a + (b-a)*t end
local function turn(a, b, t)
    local delta = (b-a+math.pi) % (2*math.pi) - math.pi
    return a + delta*t*t*(3-2*t)
end
local keys = {}
for index, route in ipairs(routes) do
    if route.key then keys[route.key] = index end
    route.jumps = {}
    route.duration = 0
    for i = 1, #route-1 do
        local a,b = route[i],route[i+1]
        local jump = b[4] > 0
        a.gap = (route.key == "agy" or route.key == "agy2") and b[4] == 9.1
        a.aim = a.gap and 4 or (i == 1 and 2 or 1.1)
        a.travel = math.sqrt((b[1]-a[1])^2+(b[2]-a[2])^2) / math.abs(b[4])
        a.yaw = heading(a,b)
        a.step = #route.jumps+1
        if jump then table.insert(route.jumps,i) end
        route.duration = route.duration + a.aim + a.travel
        if a[5] or b[5] then route.steep = true end
    end
    route.duration = route.duration + 1.8
end
keys["11"],keys.logs = keys.agy2,keys.hgy

local function pose(route, t, single)
    local first = single or 1
    local last = single or #route-1
    for i = first,last do
        local a,b = route[i],route[i+1]
        local jump = b[4] > 0
        local aim = single and 2.5 or a.aim
        if t < aim then
            local facing,anim = a.yaw,stand
            if i > first then
                facing = turn(route[i-1].yaw, facing, math.min(1,t/0.65))
                if a[4] > 0 and t < 0.23 then anim = land end
            end
            return a[1],a[2],a[3],facing,anim,i,"Aim "..math.ceil(aim-t),
                i == first and math.min(1,t*4) or 1,t/aim
        end
        t = t-aim
        if t < a.travel then
            local u = t/a.travel
            local z = lerp(a[3],b[3],u)
            local anim,action = walk,"Walk"
            if jump then
                z = z + 0.5*gravity*t*(a.travel-t)
                anim = t < 0.15 and takeoff or (t < 0.65 and air or fall)
                action = t < 0.32 and "JUMP" or "Air"
            elseif b[4] == -7 then
                anim,action = run,"Run"
            end
            return lerp(a[1],b[1],u),lerp(a[2],b[2],u),z,a.yaw,anim,i,action,1,1
        end
        t = t-a.travel
    end
    local b = route[last+1]
    return b[1],b[2],b[3],route[last].yaw,t < 0.25 and land or stand,last,
        "Finish",math.max(0,math.min(1,(1.8-t)*3)),0
end

local panel = CreateFrame("Frame", "CenturionWarsongPractice", UIParent)
panel:Hide()
panel:SetSize(424, 175)
panel:SetPoint("TOP", UIParent, "TOP", 0, -135)
panel:SetMovable(true)
panel:SetClampedToScreen(true)
panel:EnableMouse(true)
panel:RegisterForDrag("LeftButton")
panel:SetScript("OnDragStart", panel.StartMoving)
panel:SetScript("OnDragStop", panel.StopMovingOrSizing)
panel:SetBackdrop({ bgFile="Interface\\Buttons\\WHITE8X8", edgeFile="Interface\\Tooltips\\UI-Tooltip-Border", edgeSize=12 })
panel:SetBackdropColor(0.025,0.06,0.10,0.93)
panel:SetBackdropBorderColor(0.28,0.72,0.86,0.95)

local function label(font, y)
    local text = panel:CreateFontString(nil, "OVERLAY", font)
    text:SetPoint("TOP", 0, y)
    text:SetWidth(402)
    return text
end
local title = label("GameFontNormal", -10)
local cue = label("GameFontHighlightLarge", -30)
local hint = label("GameFontHighlightSmall", -56)
local bar = CreateFrame("StatusBar", nil, panel)
bar:SetPoint("TOP", 0, -86)
bar:SetSize(390, 3)
bar:SetStatusBarTexture("Interface\\Buttons\\WHITE8X8")
bar:SetStatusBarColor(0.28,0.85,1)
bar:SetMinMaxValues(0,1)

local function button(x, width, text, click, y)
    local b = CreateFrame("Button", nil, panel, "UIPanelButtonTemplate")
    b:SetPoint("BOTTOMLEFT", x, y or 9)
    b:SetSize(width, 22)
    b:SetText(text)
    b:SetScript("OnClick", click)
    return b
end
local function distance2(p,x,y,z)
    return (p[1]-x)^2 + (p[2]-y)^2 + (p[3]-z)^2
end
local directions = {"ahead","front left","left","back left","behind","back right","right","front right"}
local function bearing(start, x, y, z, yaw, distance)
    local angle = math.atan2(start[2]-y,start[1]-x) - yaw
    local direction = directions[math.floor(angle*4/math.pi+0.5)%8+1]
    local vertical = start[3]-z
    local level = math.abs(vertical) > 3 and (vertical > 0 and " above" or " below") or ""
    return ("Start  %d yd %s%s"):format(distance,direction,level)
end

local Takes = CenturionWarsongTakes
local Share = Takes.share
Share.bind(routes)
local index, route, single, elapsed, nearby, current
local recording, replay, preview, saved
local first, finish
local speed = 1
local recordButton, mineButton, guideButton, shareButton, sharedButton
local navigation = {}
local function controls()
    local busy = recording or preview
    recordButton:SetText(recording and "Finish" or preview and "Save" or "Record")
    mineButton:SetText(busy and "Retry" or "My ghost")
    guideButton:SetText(busy and "Discard" or "Guide")
    if busy or saved then mineButton:Enable() else mineButton:Disable() end
    if not busy and saved and replay == saved then shareButton:Enable() else shareButton:Disable() end
    if busy then sharedButton:Disable() else sharedButton:Enable() end
    for _,b in ipairs(navigation) do
        if recording or (preview and b.changesRoute) then b:Disable() else b:Enable() end
    end
end

local function stop()
    panel:Hide()
    ghost(false)
    recording,replay,preview,saved = nil,nil,nil,nil
    nearby = false
end

local function reset(jump)
    ghost(false)
    elapsed, nearby = 0, false
    local track = replay or route
    local step = jump and (jump-1)%#track.jumps+1
    single = step
    if step and not replay then single = route.jumps[step] end
    current = single or 1
    if replay then first,finish = Takes.window(replay,step) end
    local tag = preview and "Preview" or replay and (replay.author or "Mine")
        or ("%d:%02d"):format(math.floor(route.time/60),route.time%60)
    title:SetText(("%s    %s    [%d/%d]"):format(tag,route.name,index,#routes))
    controls()
    panel:Show()
end

local function selectLine(number)
    index = (number-1)%#routes+1
    route = routes[index]
    saved = Takes.load(route.time)
    recording,preview,replay = nil,nil,saved
    reset()
end

local function playShared(slot)
    local number,take = Share.get(slot)
    if not number then Share.list() return end
    index,route = number,routes[number]
    saved,replay = Takes.load(route.time),take
    replay.slot = slot
    reset()
end

local function beginRecording()
    recording,preview,replay = nil,nil,nil
    reset()
    recording = Takes.begin()
    if not recording then stop() return end
    title:SetText(("REC    %s    [%d/%d]"):format(route.name,index,#routes))
    controls()
end

local function finishRecording()
    local take = recording
    recording = nil
    if Takes.ready(take) then
        preview,replay = true,take
    else
        print("No jump recorded. Start recording before you jump and finish after landing.")
        replay = saved
    end
    reset()
end

local function keep()
    Takes.save(route.time,replay)
    saved,preview = replay,nil
    print(("Saved your ghost for %s on this character."):format(route.name))
    reset()
end

local function describeJump()
    if not replay then
        print("Preview a recording or select My ghost first.")
        return
    end
    local launch = replay[replay.jumps[current]]
    print(("%s   Jump %d/%d   %.6f, %.6f, %.6f   Facing %.3f degrees   %.2f yd/s (%.0f%%)   %s"):format(
        route.name,current,#replay.jumps,launch[1],launch[2],launch[3],
        math.deg(launch.yaw)%360,launch.speed,launch.speed*100/7,Takes.input(launch.mask)))
end

local function moveJump(offset)
    reset((replay and current or route[current].step)+offset)
end

local function nav(x,width,text,click,y,changesRoute)
    local b = button(x,width,text,click,y)
    b.changesRoute = changesRoute
    table.insert(navigation,b)
end
nav(12, 86, "< Route", function() selectLine(index-1) end, nil, true)
nav(99, 86, "Route >", function() selectLine(index+1) end, nil, true)
nav(186, 83, "Restart", function() elapsed = 0 end)
nav(270, 79, "Slow", function(self)
    speed = speed == 1 and 0.5 or 1
    self:SetText(speed == 1 and "Slow" or "Normal")
end)
nav(350, 62, "Stop", stop, nil, true)
nav(12, 86, "< Jump", function() moveJump(-1) end, 33)
nav(99, 86, "Jump >", function() moveJump(1) end, 33)
nav(186, 113, "Loop jump", function() moveJump(0) end, 33)
nav(300, 112, "Full route", function() reset() end, 33)

recordButton = button(12,78,"Record",function()
    if recording then finishRecording() elseif preview then keep() else beginRecording() end
end,57)
mineButton = button(91,89,"My ghost",function()
    if recording or preview then
        beginRecording()
    elseif saved then
        replay = saved
        reset()
    end
end,57)
guideButton = button(181,76,"Guide",function()
    if recording or preview then replay = saved else replay = nil end
    recording,preview = nil,nil
    reset()
end,57)

shareButton = button(258,72,"Share",function() Share.prompt(route) end,57)
sharedButton = button(331,81,"Shared",function()
    playShared(Share.nextSlot(replay and replay.slot))
end,57)

local function updateRecording(dt)
    local result = Takes.sample(recording,dt)
    if result == "left" then stop() return end
    if result then
        print(result == "limit" and "Recording limit reached." or "Position changed abruptly. Recording ended.")
        finishRecording()
        return
    end
    local f = recording[#recording]
    cue:SetText(("|cffff8562Recording|r   %.1f s   %d jumps"):format(recording.time,#recording.jumps))
    hint:SetText(("Finish after landing to preview. Retry starts a fresh take.\n%s   %.2f yd/s"):format(
        Takes.input(f.mask),f.speed))
    bar:SetValue(recording.time/Takes.limit)
end

local function updateReplay(dt,x,y,z,yaw)
    local duration = 1.5+finish-first+1
    local t = math.min(finish,first+math.max(0,elapsed-1.5))
    local px,py,pz,facing,anim,step,launch,frame = Takes.pose(replay,t,single)
    local distance = math.sqrt(distance2(launch,x,y,z))
    if (px-x)^2+(py-y)^2+(pz-z)^2 > 99^2 then
        if nearby then ghost(false) end
        nearby = false
        cue:SetText(bearing(launch,x,y,z,yaw,distance))
        hint:SetText("Move closer to the recorded path.")
        return
    end
    nearby = true
    local alpha = math.min(1,elapsed*5,(duration-elapsed)*4)
    if not ghost(px,py,pz,facing,elapsed < 1.5 and stand or anim,speed,alpha*0.64) then
        cue:SetText("Waiting for your character model")
        return
    end
    current = step
    local untilJump = launch.t-t+math.max(0,1.5-elapsed)
    local action = untilJump > 0 and ("%.1f s"):format(untilJump)
        or untilJump > -0.22 and "|cffffd45cJUMP|r" or "Replay"
    cue:SetText(("%s    %s %d/%d    %.2f yd/s"):format(action,single and "Loop" or "Jump",
        step,#replay.jumps,frame.speed))
    local delta = (launch.yaw-yaw+math.pi)%(2*math.pi)-math.pi
    local align = distance > 3 and bearing(launch,x,y,z,yaw,distance)
        or ("Takeoff %.3f yd away. Turn %s %.1f degrees."):format(
            distance,delta > 0 and "left" or "right",math.abs(delta)*180/math.pi)
    hint:SetText(align.."\n"..Takes.input(frame.mask))
    bar:SetValue(math.max(0,math.min(1,1-untilJump/1.5)))
    elapsed = (elapsed+dt*speed)%duration
end

local function setupHint(a,b,x,y,z,yaw,radius,runSpeed)
    local d = math.sqrt(distance2(a,x,y,z))
    local delta = (a.yaw-yaw+math.pi) % (2*math.pi) - math.pi
    -- One successful normal-speed lineup, measured against the original
    -- ghost. Distance alone cannot locate the runner on the ledge.
    if a.gap then
        local example = "100% example   0.529 yd away, facing 11.9 degrees left of ghost"
        if d > 3 then return bearing(a,x,y,z,yaw,d).."\n"..example end
        local left = -delta*180/math.pi
        local speedText = runSpeed and ("%.0f%%"):format(runSpeed*100/7) or ""
        local now = ("You %s   %.3f yd away, facing %.1f degrees %s of ghost"):format(
            speedText,d,math.abs(left),left >= 0 and "left" or "right")
        return now.."\n"..example
    end
    local line = ("Takeoff %.3f yd away. Turn %s %.1f degrees."):format(
        d,delta > 0 and "left" or "right",math.abs(delta)*180/math.pi)
    if d > 3 then line = bearing(a,x,y,z,yaw,d) end
    local warning = "Reconstruction"
    if a[5] or b[5] then
        warning = "|cffffb050Reconstruction. You may slide.|r"
    elseif radius and radius > 0.221 then
        warning = ("|cffffb050Radius %.3f yd, modelled at 0.221.|r"):format(radius)
    end
    if b[4] > 2.5 and runSpeed and math.abs(runSpeed-b[4]) > 0.02 then
        warning = warning..("   Your speed %.0f%%"):format(runSpeed*100/7)
    end
    return line.."\n"..warning
end

panel:SetScript("OnUpdate", function(_,dt)
    if recording then updateRecording(dt) return end
    local x,y,z,yaw,radius,runSpeed = ghost()
    if not x then stop() return end
    if replay then updateReplay(dt,x,y,z,yaw) return end
    local start = route[single or 1]
    local distance = math.sqrt(distance2(start,x,y,z))
    -- Keep playing when the user follows a long line away from its start.
    local inRange = distance <= 35
    if nearby and not inRange then
        for i = 1,#route do
            if distance2(route[i],x,y,z) <= 35*35 then inRange = true break end
        end
    end
    if not inRange then
        if nearby then ghost(false) end
        nearby, elapsed = false, 0
        cue:SetText(bearing(start,x,y,z,yaw,distance))
        hint:SetText(route.steep and "Reconstruction with steep contacts. You may slide."
            or "Reconstruction. Move within 35 yd of the start to play.")
        bar:SetValue(0)
        return
    end
    nearby = true
    local px,py,pz,facing,anim,i,action,alpha,progress = pose(route,elapsed,single)
    if not ghost(px,py,pz,facing,anim,speed,alpha*0.64) then
        cue:SetText("Waiting for your character model")
        return
    end
    current = i
    -- A walk-up and the following jump share one step number. Keep the
    -- alignment reference on the actual launch, including during the walk.
    local takeoffIndex = route.jumps[route[i].step]
    local a,b = route[takeoffIndex],route[takeoffIndex+1]
    local color = action == "JUMP" and "|cffffd45c" or "|cff68eaff"
    local pace = math.abs(b[4]) == 2.5 and "Walk" or ("%.0f%%"):format(math.abs(b[4])*100/7)
    if a.gap then pace = "Ghost "..pace end
    cue:SetText(("%s%s|r   %s %d/%d   %s"):format(color,action,
        single and "Loop" or "Jump",a.step,#route.jumps,pace))
    hint:SetText(setupHint(a,b,x,y,z,yaw,radius,runSpeed))
    bar:SetValue(progress)
    local duration = single and 2.5+route[single].travel+1.8 or route.duration
    elapsed = (elapsed+dt*speed)%duration
end)
panel:RegisterEvent("PLAYER_LEAVING_WORLD")
panel:SetScript("OnEvent", stop)

local function findRoute(cmd,x,y,z)
    if keys[cmd] then return keys[cmd] end
    if cmd == "" or cmd == "gy" then
        local best,closest
        for i,r in ipairs(routes) do
            if cmd == "" or i == keys.agy or i == keys.hgy then
                local d = distance2(r[1],x,y,z)
                if not closest or d < closest then best,closest = i,d end
            end
        end
        return best
    end
    local m,s = cmd:match("^(%d%d?):(%d%d)$")
    if m and tonumber(s) < 60 then
        local seconds = 60*tonumber(m)+tonumber(s)
        if seconds < 1196 then
            for i = #routes,1,-1 do
                if seconds >= routes[i].time then return i end
            end
            return 1
        end
    end
end

SLASH_CENTURIONWARSONGJUMP1 = "/wsgjump"
SlashCmdList.CENTURIONWARSONGJUMP = function(msg)
    local cmd = msg:lower():match("^%s*(.-)%s*$")
    if cmd == "accept" then Share.accept() return end
    if cmd == "cancel" or cmd == "decline" then Share.cancel() return end
    if cmd == "list" then Share.list() return end
    local remove = cmd:match("^forget%s+(%d+)$")
    if remove then Share.forget(tonumber(remove)) return end
    if cmd == "off" then stop() return end
    if cmd == "info" then describeJump() return end
    if recording or preview then
        if cmd == "retry" then beginRecording()
        elseif cmd == "discard" then
            recording,preview,replay = nil,nil,saved
            reset()
        elseif recording and (cmd == "finish" or cmd == "stop") then finishRecording()
        elseif preview and cmd == "save" then keep()
        else print(recording and "/wsgjump finish, retry or discard" or "/wsgjump save, retry or discard") end
        return
    end
    if cmd == "stop" then stop() return end
    -- Sending and accepting also work in the lobby. Only draw inside WSG.
    local peer,which = cmd:match("^share%s+(%S+)%s*(.*)$")
    if peer then
        local number
        if which ~= "" then
            number = keys[which] or (which ~= "gy" and findRoute(which))
        elseif panel:IsShown() and saved and replay == saved then
            number = index
        end
        if not number then
            print("Select My ghost or specify the route, e.g. /wsgjump share FriendName agy.")
            return
        end
        Share.offer(routes[number].time,peer)
        return
    end
    local x,y,z = ghost()
    if not x then
        print("Join Warsong Gulch on Eternity to practice jumps.")
        return
    end
    local slot = cmd:match("^shared%s+(%d+)$")
    if cmd == "shared" or slot then playShared(tonumber(slot) or 1) return end
    if cmd == "record" or cmd == "mine" or cmd == "guide" then
        if not panel:IsShown() then selectLine(findRoute("",x,y,z)) end
        if cmd == "record" then beginRecording()
        elseif cmd == "guide" then
            replay = nil
            reset()
        elseif saved then
            replay = saved
            reset()
        else print("Record and save a jump on this route first.") end
        return
    end
    local number = findRoute(cmd,x,y,z)
    if not number then
        print("/wsgjump for nearest, or add a time (8:42), agy, hgy, deep, 11, record, mine, info, guide or off.")
        print("/wsgjump share FriendName [route], accept, decline, cancel, list, shared [number] or forget number.")
        return
    end
    selectLine(number)
end
