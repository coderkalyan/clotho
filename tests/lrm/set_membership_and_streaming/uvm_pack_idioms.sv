// 11.4.14, 6.24.3: the statements with which the UVM library packs and unpacks its arrays.
module top;
  typedef bit bit_q_t [$];
  byte unsigned p [$] = '{8'h01, 8'h2C};
  bit bits [$];
  bit __array [];
  int VAR;
  byte data [];
  initial begin
    bits = {<< 8 {bit_q_t'({<< {p}}) }};
    $write("bits of bytes %0d: ", bits.size());
    foreach (bits[i]) $write("%b", bits[i]);
    $write("\n");
    VAR = 32'h00000006;
    { << bit { __array }} = VAR;
    $display("bits of int %0d: %b%b%b%b", __array.size(), __array[0], __array[1], __array[2], __array[3]);
    VAR = 0;
    VAR = int'({ << bit { __array }});
    $display("int %h", VAR);
    data = '{8'h11, 8'h22, 8'h33};
    { >> { data }} = { << byte { data }};
    $write("bytes %0d:", data.size());
    foreach (data[i]) $write(" %h", data[i]);
    $write("\n");
  end
endmodule
