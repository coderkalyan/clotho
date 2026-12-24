// 13.4: a function with a const ref argument may be called in a force. The force is
// reevaluated when the actual argument changes.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v = 4'd0;

  function automatic logic [3:0] f(const ref logic [3:0] x);
    return x + 4'd1;
  endfunction

  initial begin
    force v = f(a);
    #1 $display("start: %0d", v);
    a = 4'd7;
    #1 $display("a changed: %0d", v);
  end
endmodule
