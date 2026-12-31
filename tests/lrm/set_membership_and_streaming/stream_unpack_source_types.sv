// 11.4.14.3: the source of an unpack can be of any bit-stream type, also one that is not an array or a vector.
module top;
  class C;
    byte a = 8'h33;
    byte b = 8'h44;
  endclass
  struct {
    byte tag;
    byte body [$];
  } s;
  byte aa [int];
  C o;
  byte x, y;
  initial begin
    s.tag = 8'h11;
    s.body = '{8'h22};
    {>>{x, y}} = s;
    $display("struct with a queue %h %h", x, y);
    aa[7] = 8'h66;
    aa[3] = 8'h55;
    {>>{x, y}} = aa;
    $display("associative array %h %h", x, y);
    o = new;
    {>>{x, y}} = o;
    $display("object %h %h", x, y);
  end
endmodule
