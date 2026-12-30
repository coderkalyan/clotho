// 18.12 (Syntax 18-11): an argument is a variable of the scope. A signal reached through a
// virtual interface belongs to the interface instance it refers to.
interface bus;
  int data;
endinterface
module top;
  bus b();
  virtual bus v = b;
  int ok;
  initial begin
    ok = std::randomize(v.data);
    $display("ok=%0d", ok);
  end
endmodule
