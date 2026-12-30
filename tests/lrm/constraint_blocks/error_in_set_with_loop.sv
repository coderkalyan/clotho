// A true condition asks for every constraint of its set (18.5.5), so an array that cannot
// be reached is an error although another constraint of the set is false. Only the && and ||
// of a predicate and a false guard discard an error (18.5.12).
module top;
  class K;
    int v[$];
  endclass

  class C;
    rand bit r;
    bit f;
    K k;
    constraint c { r -> { f; foreach (k.v[i]) r == k.v[i]; } }
  endclass

  class E;
    rand bit r;
    bit f;
    K k;
    constraint c { if (r) { f; foreach (k.v[i]) r == 1; } else { r == 0; } }
  endclass

  C c;
  E e;

  initial begin
    c = new;
    e = new;
    $display("implication: %0d", c.randomize());
    $display("if: %0d", e.randomize());
  end
endmodule
