// 18.13.1, 18.13.2, 13.5.4: the prototypes give the arguments of $urandom and
// $urandom_range names, by which they can be bound, and an empty minval takes
// its default. Each range below holds one value.
module top;
  int unsigned a, b;

  initial begin
    $display("both by name: %0d", $urandom_range(.minval(3), .maxval(3)));
    $display("maxval by name: %0d", $urandom_range(.maxval(0)));
    $display("empty minval: %0d", $urandom_range(0, ));
    a = $urandom(5);
    b = $urandom(.seed(5));
    $display("seed by name: %b", a == b);
  end
endmodule
