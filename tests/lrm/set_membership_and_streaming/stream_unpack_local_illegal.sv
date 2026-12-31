// 11.4.14.1, 11.4.14.3: an object with local members may not be unpacked into where they are not accessible.
class C;
  local byte a;
  byte b;
endclass
module top;
  C c = new;
  initial begin
    {>>{c}} = 16'h1234;
  end
endmodule
