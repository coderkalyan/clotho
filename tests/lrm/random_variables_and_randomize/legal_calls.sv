// 18.11, 18.6.1: a local variable can be an argument inside its class. There an
// unqualified randomize() is the method of the object, so its constraints and
// hooks apply.
class C;
  rand bit [3:0] x;
  local rand bit [3:0] secret;
  int pre;
  constraint k { x < 9; }
  function void pre_randomize();
    pre++;
  endfunction
  function int set_secret(bit [3:0] value);
    return this.randomize(secret) with { secret == value; };
  endfunction
  function int get_secret();
    return secret;
  endfunction
  function int set_x(bit [3:0] value);
    return randomize(x) with { x == value; };
  endfunction
endclass

module top;
  C p = new;
  int ok;

  initial begin
    ok = p.set_secret(7);
    $display("local argument: ok=%0d secret=%0d", ok, p.get_secret());
    p.pre = 0;
    ok = p.set_x(5);
    $display("unqualified: ok=%0d x=%0d pre=%0d", ok, p.x, p.pre);
    ok = p.set_x(12);
    $display("unqualified against k: ok=%0d x=%0d", ok, p.x);
  end
endmodule
