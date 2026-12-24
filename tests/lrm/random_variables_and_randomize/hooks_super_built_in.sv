// 18.3, 18.6.2: super.pre_randomize() and super.post_randomize() are legal when
// the base class defines no hooks. The first hook sees the old value of x, the
// second the new one.
class Base;
  rand int x;
endclass

class Derived extends Base;
  int before_call, after_call;
  function void pre_randomize();
    super.pre_randomize();
    before_call = x;
  endfunction
  function void post_randomize();
    super.post_randomize();
    after_call = x;
  endfunction
endclass

module top;
  Derived p = new;
  int ok;

  initial begin
    p.x = 3;
    ok = p.randomize();
    $display("ok=%0d", ok);
    $display("pre saw %0d", p.before_call);
    $display("post saw the new value: %0d", p.after_call == p.x);
  end
endmodule
