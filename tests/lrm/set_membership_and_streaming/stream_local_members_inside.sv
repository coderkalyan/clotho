// 11.4.14.1: local members may be streamed where they are accessible, as in a method on this.
module top;
  class C;
    local byte a = 8'h12;
    byte b = 8'h34;
    function logic [15:0] pack();
      logic [15:0] r;
      r = {>>{this}};
      return r;
    endfunction
  endclass
  C c;
  initial begin
    c = new;
    $display("%h", c.pack());
  end
endmodule
