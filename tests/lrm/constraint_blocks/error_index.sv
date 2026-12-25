// A combination with a random index outside the array is not a solution, although such a
// read gives 0 in other expressions (request: ruling on evaluation errors).
module t;
  class C;
    rand bit [2:0] i;
    rand bit [1:0] a[4];
    constraint c { a[i] == 0; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      else if (c.i < 4 && c.a[c.i] != 0) failed = 1;
      seen[c.i] = 1;
    end
    $display("failed: %0d", failed);
    $write("i:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
