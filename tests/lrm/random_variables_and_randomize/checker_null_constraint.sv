// 18.11.1: randomize(null) returns whether the constraints hold for the current
// values. After a result of 0, post_randomize() is not called (18.6.3).
class C;
  rand bit [7:0] x, y;
  int pre, post;
  constraint lt { x < y; }
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.x = 3;
    p.y = 9;
    ok = p.randomize(null);
    $display("holds: ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    p.y = 2;
    p.pre = 0;
    p.post = 0;
    ok = p.randomize(null);
    $display("fails: ok=%0d x=%0d y=%0d", ok, p.x, p.y);
    $display("fails: pre=%0d post=%0d", p.pre, p.post);
  end
endmodule
