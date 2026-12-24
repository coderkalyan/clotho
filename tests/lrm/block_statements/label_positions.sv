// A label may stand before a statement wherever a statement may stand.
module m;
  localparam ONE = 1;
  int x = 1;
  initial begin
    if (x == 0) a: $display("wrong");
    else b: $display("else");
    case (x)
      0: c: $display("wrong");
      ONE: d: $display("case item");
      default: e: $display("wrong");
    endcase
    repeat (2) f: $display("loop body");
    fork
      g: $display("fork");
    join
    #1 h: $display("after delay");
  end
endmodule
