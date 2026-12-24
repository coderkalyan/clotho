// Table 28-6: the values of the MOS switches. L and H print as x, and z data gives z for every
// control, where a bufif gate gives x.
module top;
  logic d, c;
  logic [3:0] v = 4'bzx10;
  wire o1, o2, o3, o4;
  pmos  s1 (o1, d, c);
  nmos  s2 (o2, d, c);
  rpmos s3 (o3, d, c);
  rnmos s4 (o4, d, c);
  initial begin
    $display("d c : pmos nmos rpmos rnmos");
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        d = v[i];
        c = v[j];
        #1 $display("%b %b : %b %b %b %b", d, c, o1, o2, o3, o4);
      end
  end
endmodule
