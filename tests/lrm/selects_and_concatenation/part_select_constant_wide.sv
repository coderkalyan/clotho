// 11.5.1, 10.4.2: a constant part-select returns and changes adjacent bits also
// where they straddle bit 64 or bit 128, in a 4-state vector with x and z among
// them and in a 2-state one, by a blocking or a nonblocking assignment.
module t;
  logic [191:0] v;
  bit   [191:0] b;
  initial begin
    v = {64'h0000_0000_0000_000x, 64'hz000_0000_0000_0009, 64'h6000_0000_0000_0000};
    $display("logic read 64 %b", v[66:61]);
    $display("logic read 128 %b", v[130:125]);
    v = '0;
    v[66:61] = 6'b1x0z10;
    $display("logic write 64 %b", v[67:60]);
    v = '0;
    v[130:125] = 6'b1z0x10;
    $display("logic write 128 %b", v[131:124]);
    b = {64'h0000_0000_0000_0005, 64'ha000_0000_0000_0009, 64'h6000_0000_0000_0000};
    $display("bit read 64 %b", b[66:61]);
    $display("bit read 128 %b", b[130:125]);
    b = '0;
    b[66:61] = 6'b1x0z10;
    $display("bit write 64 %b", b[67:60]);
    b = '0;
    b[130:125] = 6'b110010;
    $display("bit write 128 %b", b[131:124]);
    v = '0;
    b = '0;
    v[66:61] <= 6'b1x0z10;
    b[66:61] <= 6'b101110;
    #1 $display("logic nonblocking %b", v[67:60]);
    $display("bit nonblocking %b", b[67:60]);
  end
endmodule
