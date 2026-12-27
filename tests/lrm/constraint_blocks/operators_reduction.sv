// The reduction operators over a 3-bit a (11.4.9). &a is 1 only for 7. |a is 0 only for 0. ^a is 1
// for an odd number of ones: 1, 2, 4 and 7.
module t;
  class And;
    rand bit [2:0] a;
    constraint c { (&a) == 1'b1; }
  endclass

  class Or;
    rand bit [2:0] a;
    constraint c { (|a) == 1'b0; }
  endclass

  class Xor;
    rand bit [2:0] a;
    constraint c { (^a) == 1'b1; }
  endclass

  initial begin
    And x1 = new;
    Or  x2 = new;
    Xor x3 = new;
    bit s1[8], s2[8], s3[8];
    repeat (1000) begin
      if (x1.randomize()) s1[x1.a] = 1;
      if (x2.randomize()) s2[x2.a] = 1;
      if (x3.randomize()) s3[x3.a] = 1;
    end
    $write("red-and:");
    foreach (s1[i]) if (s1[i]) $write(" %0d", i);
    $write("\nred-or:");
    foreach (s2[i]) if (s2[i]) $write(" %0d", i);
    $write("\nred-xor:");
    foreach (s3[i]) if (s3[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
