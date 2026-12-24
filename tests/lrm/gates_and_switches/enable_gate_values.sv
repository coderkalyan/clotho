// Table 28-5: the values of the three-state gates. L and H print as x, and z data counts as x.
module top;
  logic d, c;
  logic [3:0] v = 4'bzx10;
  wire o1, o2, o3, o4;
  bufif0 g1 (o1, d, c);
  bufif1 g2 (o2, d, c);
  notif0 g3 (o3, d, c);
  notif1 g4 (o4, d, c);
  initial begin
    $display("d c : bufif0 bufif1 notif0 notif1");
    for (int i = 0; i < 4; i++)
      for (int j = 0; j < 4; j++) begin
        d = v[i];
        c = v[j];
        #1 $display("%b %b : %b %b %b %b", d, c, o1, o2, o3, o4);
      end
  end
endmodule
