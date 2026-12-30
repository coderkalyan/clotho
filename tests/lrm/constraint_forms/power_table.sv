// The rules of Table 11-4, with a random base and a random exponent. The x of 0 to a
// negative power equals no value, so those combinations are not solutions, and the call finds
// one of the others (11.4.3, 18.3). Each row lists the results for exponents -4 to 3.
module t;
  class C;
    rand bit signed [2:0] b, e;
    rand bit signed [7:0] y;
    constraint base { b inside {[-3:3]}; }
    constraint p { y == b ** e; }
  endclass

  C c;
  bit seen[7][8];
  int result[7][8];
  bit failed, inconsistent;

  initial begin
    c = new;
    repeat (3000) begin
      if (c.randomize() != 1) failed = 1;
      if (seen[c.b + 3][c.e + 4] && result[c.b + 3][c.e + 4] != c.y) inconsistent = 1;
      seen[c.b + 3][c.e + 4] = 1;
      result[c.b + 3][c.e + 4] = c.y;
    end
    $display("failed: %0d", failed);
    $display("two results for one combination: %0d", inconsistent);
    for (int i = 0; i < 7; i++) begin
      $write("base %0d:", i - 3);
      for (int j = 0; j < 8; j++)
        if (seen[i][j]) $write(" %0d", result[i][j]);
        else $write(" none");
      $write("\n");
    end
  end
endmodule
