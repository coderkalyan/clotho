// 28.9: the values of cmos, an nmos on the third terminal in parallel with a pmos on the fourth,
// and of rcmos, the same pair of resistive switches, when a control is x or z. Each entry is
// cmos/rcmos. L and H print as x, and --- stands for a pair of known controls, which is not applied.
module top;
  logic d, n, p;
  logic [3:0] v = 4'bzx10;
  wire c, r;
  cmos  s1 (c, d, n, p);
  rcmos s2 (r, d, n, p);
  initial begin
    $display("d n : p=0 p=1 p=x p=z");
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        $write("%b %b :", v[i], v[j]);
        for (int k = 0; k < 4; k++)
          if (j < 2 && k < 2)
            $write(" ---");
          else begin
            d = v[i];
            n = v[j];
            p = v[k];
            #1 $write(" %b/%b", c, r);
          end
        $display("");
      end
  end
endmodule
