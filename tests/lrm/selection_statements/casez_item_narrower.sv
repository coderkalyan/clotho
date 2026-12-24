// 12.5.1 with 12.5: a shorter unsigned item is extended with zeros, which are
// compared, although its leftmost bit is z.
module top;
  task check(logic [7:0] v);
    casez (v)
      4'b???1: $display("%h: match", v);
      default: $display("%h: default", v);
    endcase
  endtask

  initial begin
    check(8'h05);
    check(8'h15);
  end
endmodule
