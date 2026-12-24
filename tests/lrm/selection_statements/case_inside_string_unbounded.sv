// 12.5.4 with 11.4.13: $ as the low or high bound of a string range stands for
// the lowest or highest string, and the other bound is included. Strings are
// ordered lexicographically (Table 6-9), whatever their lengths.
module top;
  task check(string label, string s);
    case (s) inside
      [$:"c"]: $display("%s: up to c", label);
      ["m":$]: $display("%s: from m", label);
      default: $display("%s: default", label);
    endcase
  endtask

  initial begin
    check("empty", "");
    check("abcd", "abcd");
    check("c", "c");
    check("ca", "ca");
    check("lz", "lz");
    check("m", "m");
    check("zebra", "zebra");
  end
endmodule
