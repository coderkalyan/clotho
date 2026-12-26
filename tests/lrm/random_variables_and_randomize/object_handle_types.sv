// 18.5.8, 18.4.2, 18.6.2: an object reached through handles of its class, of a base
// class and of an interface class is one object: each call takes it once.
interface class Named;
endclass

class Base;
  randc bit [3:0] c;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Derived extends Base implements Named;
endclass

class Holder;
  rand Base b;
  rand Derived d;
  rand Named i;
endclass

module top;
  Holder h = new;
  Derived o = new;
  bit [15:0] seen;
  int ok;

  initial begin
    h.b = o;
    h.d = o;
    h.i = o;
    repeat (16) begin
      ok += h.randomize();
      seen[o.c] = 1;
    end
    $display("ok=%0d seen=%h pre=%0d post=%0d", ok, seen, o.pre, o.post);
  end
endmodule
