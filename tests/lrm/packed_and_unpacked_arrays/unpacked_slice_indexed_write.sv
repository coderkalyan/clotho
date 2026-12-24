module top;
  int d [7:0];
  int u [0:7];
  int p [2] = '{90, 91};
  int i;
  initial begin
    for (i = 0; i < 8; i++) begin
      d[i] = i;
      u[i] = i;
    end
    i = 2;
    d[i +: 2] = p;
    u[i +: 2] = p;
    i = 6;
    d[i -: 2] = p;
    u[i -: 2] = p;
    $write("d");
    for (i = 0; i < 8; i++) $write(" %0d", d[i]);
    $write("\nu");
    for (i = 0; i < 8; i++) $write(" %0d", u[i]);
    $display("");
  end
endmodule
