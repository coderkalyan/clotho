// 23.2.2.1 Example 6: a port list may name one internal net twice. The two inputs
// are tied together, so both connections drive the net.
module child(a, a);
  input a;
endmodule

module top;
  child one(1'b1, 1'bz);
  child other(1'bz, 1'b1);
  child both(1'b1, 1'b0);

  initial begin
    #1 $display("first connection %b", one.a);
    $display("second connection %b", other.a);
    $display("conflict %b", both.a);
  end
endmodule
