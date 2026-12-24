// 12.5.1: z bits of an item, written ?, are not compared; the others are.
// The items are those of Example 1.
module top;
  task check(logic [7:0] ir);
    casez (ir)
      8'b1???????: $display("%b: 1", ir);
      8'b01??????: $display("%b: 2", ir);
      8'b00010???: $display("%b: 3", ir);
      8'b000001??: $display("%b: 4", ir);
      default:     $display("%b: default", ir);
    endcase
  endtask

  initial begin
    check(8'b10000000);
    check(8'b01111111);
    check(8'b00010101);
    check(8'b00000110);
    check(8'b00100000);
  end
endmodule
