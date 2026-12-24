// 6.19: an enumeration needs no type name; variables of one declaration share its type.
module top;
  enum {red, yellow, green} light1, light2;
  var enum bit {clear, error} status;
  initial begin
    light1 = green;
    light2 = light1;
    status = error;
    $display("%0d %0d", light2, status);
  end
endmodule
