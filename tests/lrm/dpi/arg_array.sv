// 35.5.6, 35.7, 7.6: fixed-size arrays as arguments. A call from SystemVerilog pairs
// elements left to right, not by lowest index as the C layout would.
module t;
  import "DPI-C" function void imp_array(input int a [1:3], output int o [0:1][2:1]);
  export "DPI-C" function exp_array;
  function void exp_array(input int a [1:3], output int o [0:1][2:1]);
    o[0][2] = a[1];
    o[0][1] = a[2];
    o[1][2] = a[3];
    o[1][1] = -1;
  endfunction
  int b [7:5];
  int p [0:1][0:1];
  initial begin
    b[7] = 70;
    b[6] = 60;
    b[5] = 50;
    exp_array(b, p);
    $display("%0d %0d %0d %0d", p[0][0], p[0][1], p[1][0], p[1][1]);
  end
endmodule
