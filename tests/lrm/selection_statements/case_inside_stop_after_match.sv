// 12.5.4 with 12.5: case-inside also stops at the first match. Both members of
// the second item match, so one of them is evaluated, whichever comes first
// (11.4.13 leaves that open). With the first item, that makes two evaluations.
module top;
  int v = 5;
  int calls = 0;

  function automatic int item(int value);
    calls++;
    return value;
  endfunction

  initial begin
    case (v) inside
      item(4):          $display("took first");
      item(5), item(5): $display("took second");
      item(5):          $display("took third");
    endcase
    $display("calls=%0d", calls);
  end
endmodule
