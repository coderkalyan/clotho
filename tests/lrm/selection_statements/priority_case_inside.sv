// 12.5.4: the LRM's priority case inside, with values that it says match. None
// is a violation.
module top;
  task check(logic [2:0] status);
    priority case (status) inside
      1, 3:          $display("%b: task1", status);
      3'b0?0, [4:7]: $display("%b: task2", status);
    endcase
  endtask

  initial begin
    check(3'b001);
    check(3'b011);
    check(3'b010);
    check(3'b0x0);
    check(3'b0z0);
    check(3'b111);
  end
endmodule
