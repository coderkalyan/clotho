// 12.5: any expression of an item's list selects the item.
module top;
  task check(int v);
    case (v)
      1, 2, 3: $display("%0d: list", v);
      4:       $display("%0d: single", v);
    endcase
  endtask

  initial begin
    check(1);
    check(2);
    check(3);
    check(4);
  end
endmodule
