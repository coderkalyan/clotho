// The target follows its operand however the operand is written.
module top;
  logic [3:0] a, y;
  assign y = a;

  task put(input logic [3:0] v);
    a = v;
  endtask

  task get(output logic [3:0] o);
    o = 4'd2;
  endtask

  function void fput(input logic [3:0] v);
    a = v;
  endfunction

  initial begin
    put(4'd1);
    #1 $display("task body      y=%0d", y);
    get(a);
    #1 $display("task output    y=%0d", y);
    fput(4'd3);
    #1 $display("void function  y=%0d", y);
    a <= 4'd4;
    #1 $display("nonblocking    y=%0d", y);
    fork
      a = 4'd5;
    join
    #1 $display("fork           y=%0d", y);
  end
endmodule
