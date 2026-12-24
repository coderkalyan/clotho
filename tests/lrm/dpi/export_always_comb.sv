// 35.7, 9.2.2.2.1: always_comb is sensitive to what an exported function reads.
module t;
  int x = 2;
  int gain = 3;
  int y;
  export "DPI-C" function scaled;
  function int scaled(int a);
    return a * gain;
  endfunction
  always_comb y = scaled(x);
  initial begin
    #1 $display("start %0d", y);
    gain = 5;
    #1 $display("gain changed %0d", y);
  end
endmodule
