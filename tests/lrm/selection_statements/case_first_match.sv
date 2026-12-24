// 12.5: the first matching item ends the search. Its statement alone executes:
// neither the next item nor a later match does. An item that repeats a value
// still matches its other values.
module top;
  task check(logic [7:0] v);
    case (v)
      4'd3:       $display("%0d: first", v);
      8'd3, 8'd5: $display("%0d: second", v);
      default:    $display("%0d: default", v);
    endcase
  endtask

  initial begin
    check(3);
    check(5);
  end
endmodule
