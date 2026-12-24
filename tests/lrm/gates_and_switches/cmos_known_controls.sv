// 28.9: the values of cmos, an nmos on the third terminal in parallel with a pmos on the fourth,
// and of rcmos, the same pair of resistive switches, for known controls. Each entry is cmos/rcmos.
module top;
  logic d, n, p;
  logic [3:0] v = 4'bzx10;
  wire c, r;
  cmos  s1 (c, d, n, p);
  rcmos s2 (r, d, n, p);
  initial begin
    $display("d n : p=0 p=1");
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 2; j++) begin
        d = v[i];
        n = v[j];
        $write("%b %b :", d, n);
        for (int k = 0; k < 2; k++) begin
          p = v[k];
          #1 $write(" %b/%b", c, r);
        end
        $display("");
      end
  end
endmodule
