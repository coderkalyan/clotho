// 12.5.3: priority-case acts on the first match only, and a second matching
// item is no violation. The items are those of the LRM's example.
module top;
  bit [2:0] a = 0;

  initial begin
    priority casez (a)
      3'b00?: $display("0 or 1");
      3'b0??: $display("2 or 3");
    endcase
  end
endmodule
