interface ifc;
  int d;
endinterface

module top;
  ifc i0();
  virtual ifc v [2][2];
  int i, j;
  initial begin
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        v[i][j] = i0;
    i = 2;
    j = -1;
    $display("%b %b", v[0][i] == null, v[1][j] == null);
  end
endmodule
