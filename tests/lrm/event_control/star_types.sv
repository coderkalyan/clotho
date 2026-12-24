// 9.4.2.2: @* also adds a string whose method is called and a static property.
class Counter;
  static int count;

  static function void bump();
    count = count + 1;
  endfunction
endclass

module top;
  string s = "ab";
  int length, total;

  always @* begin
    length = s.len();
    $display("string at %0d", $time);
  end

  always @* begin
    total = Counter::count;
    $display("static property at %0d", $time);
  end

  initial begin
    #1 s = "abc";
    #1 Counter::bump();
  end
endmodule
