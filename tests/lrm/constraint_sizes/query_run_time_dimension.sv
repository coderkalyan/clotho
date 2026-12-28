// The dimension of $size can be a variable. Dimension 1 is the dynamic one, with the
// size that this call has chosen. Dimension 2 is the packed one, with 8 bits.
module top;
  class C;
    int n, dim;
    rand bit [7:0] a[];
    rand int x;
    constraint sizes { a.size() == n; }
    constraint query { x == $size(a, dim); }
  endclass

  C c;
  int ok;

  task call(int n, int dim);
    c.n = n;
    c.dim = dim;
    ok = c.randomize();
    $display("dim=%0d ok=%0d size=%0d x=%0d", dim, ok, c.a.size(), c.x);
  endtask

  initial begin
    c = new;
    c.a = new[1];
    call(3, 1);
    call(5, 1);
    call(4, 2);
  end
endmodule
