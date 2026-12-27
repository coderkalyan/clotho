// An x bit in a state member of an inside set is an evaluation error (18.3, 18.5.12). It fails
// the call from state alone, so the call returns 0 and changes nothing.
module t;
  class C;
    rand bit [3:0] x;
    logic [3:0] s = 4'bx0x0;
    constraint c { x inside {s}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
