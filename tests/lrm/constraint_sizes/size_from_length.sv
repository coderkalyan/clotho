// The example of 18.4: the array gets len elements, all of them random. The old
// array is empty, and the elements that are added start as x. Over all elements,
// every bit is 1 at least once and 0 at least once.
module top;
  class C;
    rand bit [7:0] len;
    rand integer data[];
    constraint db { data.size == len; }
  endclass

  C c;
  int fails, wrong_size, unknown;
  bit [31:0] ones, zeros;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) fails++;
      if (c.data.size() != c.len) wrong_size++;
      for (int i = 0; i < c.data.size(); i++) begin
        if ($isunknown(c.data[i])) unknown++;
        ones |= c.data[i];
        zeros |= ~c.data[i];
      end
    end
    $display("fails=%0d wrong_size=%0d unknown=%0d", fails, wrong_size, unknown);
    $display("ones=%h zeros=%h", ones, zeros);
  end
endmodule
