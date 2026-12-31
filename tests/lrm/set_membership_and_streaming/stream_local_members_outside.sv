// 11.4.14.1: a handle shall not be streamed where the object's local members are inaccessible.
module top;
  class C;
    local byte a;
    byte b;
  endclass
  C c;
  logic [15:0] r;
  initial begin
    c = new;
    r = {>>{c}};
  end
endmodule
