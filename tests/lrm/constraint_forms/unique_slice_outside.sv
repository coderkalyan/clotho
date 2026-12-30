// A slice of a random array that lies outside it, wholly or in part, makes randomize() fail.
// The missing elements are evaluation errors, or the x that a read of a 4-state array returns
// for them (7.4.5), which a constraint does not allow (18.3).
module t;
  class C;
    rand logic [1:0] a[4];
    rand logic [1:0] b;
    int k;
    constraint u { unique {b, a[k +: 2]}; }
  endclass

  C c;

  function automatic void show(int k);
    c.k = k;
    $display("k=%0d returned %0d", k, c.randomize());
  endfunction

  initial begin
    c = new;
    show(2);
    show(3);
    show(-1);
    show(5);
  end
endmodule
