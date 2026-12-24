// 12.5.2: case (1) compares each item with the value 1; it does not test
// whether the item is true.
module top;
  logic [1:0] two = 2, one = 1;

  initial begin
    case (1)
      two: $display("two");
      one: $display("one");
    endcase
  end
endmodule
