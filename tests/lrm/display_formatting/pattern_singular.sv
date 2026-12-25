// %p and %0p print a singular expression as an element of an aggregate: a
// string in quotes, an enumeration by name.
module top;
  typedef enum {ON, OFF} switch_t;
  switch_t e = OFF;
  string s = "a b";
  string none = "";
  initial begin
    $display("string %p;", s);
    $display("empty string %p;", none);
    $display("enum %p;", e);
    $display("short %0p;%0p;", s, e);
  end
endmodule
