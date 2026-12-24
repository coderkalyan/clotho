// 12.5 with 11.4.5 and Table 11-1: a case expression may be a string, and only
// an equal string matches it.
module top;
  task check(string s);
    case (s)
      "ab":    $display("%s: ab", s);
      "b":     $display("%s: b", s);
      default: $display("%s: default", s);
    endcase
  endtask

  initial begin
    check("ab");
    check("b");
    check("cab");
  end
endmodule
