// 12.5: an item with a null statement still matches and ends the search.
module top;
  int v = 1, p = 1;

  initial begin
    case (v)
      p: ;
      1: $display("one");
      default: $display("default");
    endcase
    $display("done");
  end
endmodule
