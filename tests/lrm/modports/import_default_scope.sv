// 25.7, 13.5.3: a default argument value in a prototype is evaluated in the
// interface, at each call, and not in the scope of the caller.
interface bus;
  int k = 7;
  modport mp (import function int echo(int x = k));
  function int echo(int x);
    return x;
  endfunction
endinterface

module user (bus.mp p);
  int k = 99;
  initial begin
    #1 $display("first call %0d", p.echo());
    #2 $display("second call %0d", p.echo());
  end
endmodule

module top;
  bus b();
  user u(.p(b));
  initial #2 b.k = 8;
endmodule
