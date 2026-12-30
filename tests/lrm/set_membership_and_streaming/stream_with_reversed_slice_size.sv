// 11.4.14.2, 11.4.14.3: << reverses the order of slices of the given size and keeps the order of bits in each slice.
// The bits that are unpacked are a whole number of slices in each statement.
module top;
  byte n;
  byte a [];
  byte f [0:3];
  initial begin
    n = 1;
    {<<16{n, a with [0 +: n]}} = 32'hA2_A3_03_A1;
    $display("whole: n %h a %0d: %h %h %h", n, a.size(), a[0], a[1], a[2]);
    n = 0;
    {<<16{n, f with [n +: 3]}} = 40'hB2_B3_01_B1_44;
    $display("leftmost: n %h f %h %h %h %h", n, f[0], f[1], f[2], f[3]);
    n = 0;
    f = '{default: 0};
    {<<{n, f with [n +: 1]}} = 24'h85_80_FF;
    $display("bits: n %h f %h %h %h %h", n, f[0], f[1], f[2], f[3]);
  end
endmodule
