// The function can be a static method, a method of another object that uses the state of that
// object, or an automatic function of the module (18.5.11).
module t;
  class Adder;
    int k = 3;
    function bit [3:0] add(bit [3:0] v);
      return v + k;
    endfunction
  endclass

  function automatic bit [3:0] triple(bit [3:0] v);
    return 3 * v;
  endfunction

  class C;
    Adder adder = new;
    rand bit [1:0] y;
    rand bit [3:0] a, b, d;
    static function bit [3:0] twice(bit [3:0] v);
      return 2 * v;
    endfunction
    constraint c {
      a == twice(y);
      b == adder.add(y);
      d == triple(y);
    }
  endclass

  C c;
  int failures;
  bit a_ok, b_ok, d_ok;

  initial begin
    c = new;
    a_ok = 1;
    b_ok = 1;
    d_ok = 1;
    repeat (200) begin
      if (c.randomize() != 1) failures++;
      if (c.a != 2 * c.y) a_ok = 0;
      if (c.b != c.y + 3) b_ok = 0;
      if (c.d != 3 * c.y) d_ok = 0;
    end
    $display("failures: %0d", failures);
    $display("static method: %b", a_ok);
    $display("other object: %b", b_ok);
    $display("module function: %b", d_ok);
  end
endmodule
