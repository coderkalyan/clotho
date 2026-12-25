// The output variable can be an array element or a structure member. Its neighbours
// keep their values, and its index is evaluated once.
module output_element;
  typedef struct {
    string text;
    logic [15:0] code;
  } item_t;

  string names [0:2];
  item_t item;
  int calls;

  function int take();
    calls++;
    return calls;
  endfunction

  initial begin
    names[0] = "zero";
    names[1] = "one";
    names[2] = "two";
    item.text = "text";
    item.code = 16'h1234;
    $swrite(names[take()], "n%0d", 7);
    $display("element: %s %s %s, calls %0d", names[0], names[1], names[2], calls);
    $sformat(item.code, "%0d", 89);
    $display("vector member: %s %h", item.text, item.code);
    $sformat(item.text, "%0d", 5);
    $display("string member: %s %h", item.text, item.code);
  end
endmodule
