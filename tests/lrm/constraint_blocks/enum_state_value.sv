// An enum variable that is a state variable may hold a value without a name, and the call
// still succeeds (18.3, 18.8, 18.11.1).
module t;
  typedef enum bit [2:0] {A = 1, B = 3} e_t;

  class C;
    rand e_t e;
    rand bit [2:0] x;
    constraint c { x == e; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.e.rand_mode(0);
    c.e = e_t'(5);
    ret = c.randomize();
    $display("inactive returned %0d: x=%0d e=%0d", ret, c.x, int'(c.e));
    c.e.rand_mode(1);
    ret = c.randomize(null);
    $display("null returned %0d: x=%0d e=%0d", ret, c.x, int'(c.e));
  end
endmodule
