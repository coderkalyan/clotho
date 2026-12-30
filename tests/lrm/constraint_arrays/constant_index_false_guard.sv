// With N = 2, the constant index 2 is past the end, but the guard is false, so
// there is no constraint and the class is legal. With N = 4, the constraint
// applies.
module top;
  class C #(int N = 2);
    rand bit [1:0] a[N];
    constraint c { N > 2 -> a[2] == 1; }
  endclass

  C #(2) c2;
  C #(4) c4;
  bit [15:0] seen2;  // indexed by {c2.a[0], c2.a[1]}
  bit [3:0] seen4;   // indexed by c4.a[2]
  int fails2, fails4;

  initial begin
    c2 = new;
    c4 = new;
    repeat (600) begin
      if (c2.randomize() != 1) fails2++;
      if (c4.randomize() != 1) fails4++;
      seen2[{c2.a[0], c2.a[1]}] = 1;
      seen4[c4.a[2]] = 1;
    end
    $display("N=2: fails=%0d seen=%b", fails2, seen2);
    $display("N=4: fails=%0d seen=%b", fails4, seen4);
  end
endmodule
