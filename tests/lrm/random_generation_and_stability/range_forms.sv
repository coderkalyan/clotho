// 18.13.2: the range includes both bounds, the bounds may come in either
// order, and an omitted minval is 0.
module top;
  function automatic int unsigned one(int form);
    case (form)
      0:       return $urandom_range(12, 5);
      1:       return $urandom_range(5, 12);
      default: return $urandom_range(7);
    endcase
  endfunction

  task automatic check(string name, int form, int unsigned lo);
    int unsigned v;
    int          outside;
    bit [7:0]    seen;
    repeat (1000) begin
      v = one(form);
      if (v < lo || v > lo + 7) outside++;
      else seen[v - lo] = 1;
    end
    $display("%s: outside=%0d seen=%b", name, outside, seen);
  endtask

  initial begin
    check("max, min", 0, 5);
    check("min, max", 1, 5);
    check("max only", 2, 0);
  end
endmodule
