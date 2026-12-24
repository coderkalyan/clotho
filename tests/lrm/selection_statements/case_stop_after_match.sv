// 12.5: item expressions are evaluated and compared one at a time, and the
// first match ends the search. Neither the rest of its list nor a later item is
// evaluated, in a plain case or a priority case.
module top;
  int v = 5;

  function automatic int item(int id, int value);
    $display("eval %0d", id);
    return value;
  endfunction

  initial begin
    $display("case");
    case (v)
      item(1, 4):             $display("took 1");
      item(2, 5), item(3, 5): $display("took 2 or 3");
      item(4, 5):             $display("took 4");
    endcase

    $display("priority case");
    priority case (v)
      item(1, 4):             $display("took 1");
      item(2, 5), item(3, 5): $display("took 2 or 3");
      item(4, 5):             $display("took 4");
    endcase
  end
endmodule
