// The current instance can be cast inside its class even with a local member.
module top;
  class C;
    local int x = 7;
    function int raw();
      return int'(this);
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    $display("this %0d", o.raw());
  end
endmodule
