// A typedef matches the type it renames, so these type parameters match.
interface bus #(parameter type T = int);
  T d;
endinterface

module top;
  typedef byte octet;
  bus #(octet) b();
  virtual bus #(byte) v;

  initial begin
    v = b;
    v.d = 8'hff;
    $display("%0d", b.d);
  end
endmodule
