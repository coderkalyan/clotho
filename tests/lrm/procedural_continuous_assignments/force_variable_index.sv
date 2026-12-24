// 10.6.1, 10.6.2, 4.9.2: by a ruling on 4.9.2, a variable index in the target is read once,
// when the statement executes. The force or assign stays on that element, and release and
// deassign act on the element that the index names when they execute.
module top;
  logic [3:0] m [0:1] = '{4'd1, 4'd2};
  logic [3:0] a = 4'd5;
  int i = 0;

  initial begin
    force m[i] = a;
    i = 1;
    #1 a = 4'd6;
    #1 $display("forced, index and source changed: %0d %0d", m[0], m[1]);
    m[0] = 4'd3;
    m[1] = 4'd4;
    #1 $display("both written: %0d %0d", m[0], m[1]);
    release m[i];
    m[0] = 4'd3;
    #1 $display("other element released: %0d %0d", m[0], m[1]);
    i = 0;
    release m[i];
    m[0] = 4'd3;
    #1 $display("forced element released: %0d %0d", m[0], m[1]);

    assign m[i] = a;
    i = 1;
    #1 a = 4'd7;
    #1 $display("assigned, index and source changed: %0d %0d", m[0], m[1]);
    deassign m[i];
    m[0] = 4'd3;
    #1 $display("other element deassigned: %0d %0d", m[0], m[1]);
    i = 0;
    deassign m[i];
    m[0] = 4'd3;
    #1 $display("assigned element deassigned: %0d %0d", m[0], m[1]);
  end
endmodule
