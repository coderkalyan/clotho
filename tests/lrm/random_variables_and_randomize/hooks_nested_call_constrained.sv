// 18.6.2: the hooks may randomize other objects that have constraints. Each
// call is solved with its own constraints and state.
class Helper;
  rand bit [7:0] h;
  constraint k { h == 30; }
endclass

class Other;
  rand bit [7:0] v;
  bit [7:0] want;
  constraint k { v == want; }
endclass

class Parent;
  Helper helper = new;
  Other other = new;
  rand bit [7:0] x;
  bit [7:0] lim;
  int ok_pre, ok_post;
  constraint k { x == lim + 1; }
  function void pre_randomize();
    ok_pre = helper.randomize();
    lim = helper.h;
  endfunction
  function void post_randomize();
    other.want = x + 1;
    ok_post = other.randomize();
  endfunction
endclass

module top;
  Parent p = new;
  int ok;
  initial begin
    ok = p.randomize();
    $display("in pre: ok=%0d h=%0d", p.ok_pre, p.helper.h);
    $display("outer: ok=%0d x=%0d", ok, p.x);
    $display("in post: ok=%0d v=%0d", p.ok_post, p.other.v);
  end
endmodule
