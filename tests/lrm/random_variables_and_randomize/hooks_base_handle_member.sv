// 18.6.2: pre_randomize() and post_randomize() appear to behave as virtual
// methods, so a random object member gets the hooks of its object's class,
// whatever the class of the handle that reaches it.
class Base;
  rand int v;
endclass

class Derived extends Base;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand Base h;
  rand Base arr [2];
endclass

module top;
  Parent p = new;
  Derived one = new;
  Derived a0 = new;
  Derived a1 = new;
  int ok;

  initial begin
    p.h = one;
    p.arr[0] = a0;
    p.arr[1] = a1;
    repeat (3) ok += p.randomize();
    $display("ok=%0d", ok);
    $display("member %0d %0d", one.pre, one.post);
    $display("elements %0d %0d, %0d %0d", a0.pre, a0.post, a1.pre, a1.post);
  end
endmodule
