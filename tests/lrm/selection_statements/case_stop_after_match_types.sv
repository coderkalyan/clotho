// 12.5, 12.5.4: the search stops at the first match within a list, also for a
// string case expression and for a real one with inside. Both members of the
// real list match, because 11.4.13 leaves open which is evaluated first.
module top;
  string s = "ab";
  real   r = 1.5;
  int    calls;

  function automatic string text(string value);
    calls++;
    return value;
  endfunction

  function automatic real number(real value);
    calls++;
    return value;
  endfunction

  initial begin
    calls = 0;
    case (s)
      text("ab"), text("cd"): $display("string: match, calls=%0d", calls);
      default:                $display("string: default, calls=%0d", calls);
    endcase

    calls = 0;
    case (r) inside
      number(1.5), number(1.5): $display("real inside: match, calls=%0d", calls);
      default:                  $display("real inside: default, calls=%0d", calls);
    endcase
  end
endmodule
