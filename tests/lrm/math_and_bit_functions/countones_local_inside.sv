// 20.9, 11.4.14.1: $countones streams its argument, so an object with local members can be counted where they are
// accessible, also one that is not this.
class C;
  local byte a = 7;
  function int count(C other);
    return $countones(other);
  endfunction
endclass
module top;
  C c = new, other = new;
  initial begin
    $display("%0d", c.count(other));
  end
endmodule
