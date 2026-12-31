// Ruling on 11.4.14.3 and 6.24.3: a source that is a handle is taken as in a cast, which allows local members only for
// this.
class C;
  local byte a = 7;
  function byte first(C other);
    byte x;
    {>>{x}} = other;
    return x;
  endfunction
endclass
module top;
  C c = new, other = new;
  initial begin
    $display("%0d", c.first(other));
  end
endmodule
