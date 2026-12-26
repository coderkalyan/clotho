// A function has to be automatic "or preserve no state information". This one has the static
// lifetime that is the default in a module, and its result depends on the argument only (13.4.2,
// 18.5.11). It is called twice with different arguments.
module t;
  function bit [3:0] plus_one(bit [3:0] v);
    return v + 1;
  endfunction

  class C;
    rand bit [2:0] y, z;
    rand bit [3:0] a, b;
    constraint c {
      a == plus_one(y);
      b == plus_one(z);
    }
  endclass

  C c;
  int failures;
  bit wrong;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failures++;
      if (c.a != c.y + 1 || c.b != c.z + 1) wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
  end
endmodule
