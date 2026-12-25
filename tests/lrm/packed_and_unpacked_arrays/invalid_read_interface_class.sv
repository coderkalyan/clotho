interface class Getter;
  pure virtual function int get();
endclass

class One implements Getter;
  virtual function int get();
    return 1;
  endfunction
endclass

module top;
  Getter h [2][2];
  One a;
  int i, j;
  initial begin
    a = new;
    for (i = 0; i < 2; i++)
      for (j = 0; j < 2; j++)
        h[i][j] = a;
    i = 2;
    j = -1;
    $display("%b %b", h[0][i] == null, h[1][j] == null);
  end
endmodule
