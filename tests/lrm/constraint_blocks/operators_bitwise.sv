// The bitwise operators over 2-bit operands (11.4.8). (a & b) == 01 holds for (1,1), (1,3) and
// (3,1). (a | b) == 01 holds for (0,1), (1,0) and (1,1). (a ^ b) == 11 holds for (0,3), (1,2), (2,1)
// and (3,0). ~a == b with a == 01 gives b == 10, so (1,2).
module t;
  class And;
    rand bit [1:0] a, b;
    constraint c { (a & b) == 2'b01; }
  endclass

  class Or;
    rand bit [1:0] a, b;
    constraint c { (a | b) == 2'b01; }
  endclass

  class Xor;
    rand bit [1:0] a, b;
    constraint c { (a ^ b) == 2'b11; }
  endclass

  class Not;
    rand bit [1:0] a, b;
    constraint c { ~a == b; a == 2'b01; }
  endclass

  initial begin
    And x1 = new;
    Or  x2 = new;
    Xor x3 = new;
    Not x4 = new;
    bit s1[4][4], s2[4][4], s3[4][4], s4[4][4];
    repeat (1000) begin
      if (x1.randomize()) s1[x1.a][x1.b] = 1;
      if (x2.randomize()) s2[x2.a][x2.b] = 1;
      if (x3.randomize()) s3[x3.a][x3.b] = 1;
      if (x4.randomize()) s4[x4.a][x4.b] = 1;
    end
    $write("and:");
    foreach (s1[i, j]) if (s1[i][j]) $write(" %0d%0d", i, j);
    $write("\nor:");
    foreach (s2[i, j]) if (s2[i][j]) $write(" %0d%0d", i, j);
    $write("\nxor:");
    foreach (s3[i, j]) if (s3[i][j]) $write(" %0d%0d", i, j);
    $write("\nnot:");
    foreach (s4[i, j]) if (s4[i][j]) $write(" %0d%0d", i, j);
    $write("\n");
  end
endmodule
