// A state index outside an array makes randomize() fail even if the elements are 2-state, for
// which 7.4.5 gives a read the value 0. By ruling, an invalid index is an evaluation error in a
// constraint (18.5.12). This holds for a random and for a non-random array.
module t;
  class C;
    rand bit [1:0] a[3];
    bit [1:0] s[3];
    rand bit [1:0] b;
    int k;
    constraint random_array { unique {a[k], b}; }
    constraint state_array { unique {s[k], b}; }
  endclass

  C c;

  initial begin
    c = new;
    c.k = 5;
    c.state_array.constraint_mode(0);
    $display("random array: returned %0d", c.randomize());
    c.random_array.constraint_mode(0);
    c.state_array.constraint_mode(1);
    $display("state array: returned %0d", c.randomize());
  end
endmodule
