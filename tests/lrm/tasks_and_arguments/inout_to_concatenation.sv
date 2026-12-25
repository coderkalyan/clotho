// 13.5, 11.4.12: the operands of the concatenation are passed in as one value, and take their
// own bits of the result. 10.6.2: a forced operand keeps its value.
module t;
  logic [3:0] m [2];
  logic [7:0] c;
  task increment(inout logic [15:0] o); o = o + 1; endtask
  initial begin
    m = '{4'ha, 4'hb};
    c = 8'hff;
    increment({m[0], m[1], c});
    $display("%h %h %h", m[0], m[1], c);
    force c = 8'hff;
    increment({m[0], m[1], c});
    $display("%h %h %h", m[0], m[1], c);
  end
endmodule
