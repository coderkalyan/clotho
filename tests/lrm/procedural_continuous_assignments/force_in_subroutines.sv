// 13.4.4, 10.6.2: a force does not block, so a function may execute it. A function of a
// module acts on the net of the instance it is called in. A force made in a function or a
// task can be ended by its caller.
module child (input logic [3:0] d);
  wire [3:0] w;

  assign w = d;

  function void hold();
    force w = 4'b1111;
  endfunction
endmodule

module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v;

  assign v = a;

  child u0 (.d(4'b0001));
  child u1 (.d(4'b0110));

  task force_v();
    force v = 4'd9;
  endtask

  initial begin
    #1 u0.hold();
    #1 $display("first forced by a function: %b %b", u0.w, u1.w);
    u1.hold();
    #1 $display("both forced: %b %b", u0.w, u1.w);
    release u0.w;
    release u1.w;
    #1 $display("both released by the caller: %b %b", u0.w, u1.w);

    force_v();
    #1 $display("variable forced by a task: %0d", v);
    release v;
    #1 $display("variable released by the caller: %0d", v);
  end
endmodule
