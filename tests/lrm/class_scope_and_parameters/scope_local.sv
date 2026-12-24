// 8.18, 8.23: :: does not open a local member to code outside the class.
class C;
  local static int secret = 1;
endclass

module t;
  initial $display("%0d", C::secret);
endmodule
