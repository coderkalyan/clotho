// Descriptors combined with bitwise OR direct the output to every file whose bit is
// set, and to the standard output when bit 0 is set. It is one call, so its arguments
// are evaluated once.
module mcd_or;
  integer a, b, c;
  int calls;

  function int take();
    calls++;
    return calls;
  endfunction

  task show(string label, string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("%s [", label);
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    a = $fopen("file_output_and_string_formatting_mcd_or_a.txt");
    b = $fopen("file_output_and_string_formatting_mcd_or_b.txt");
    c = $fopen("file_output_and_string_formatting_mcd_or_c.txt");
    $fdisplay(a | b, "to a and b");
    $fdisplay(b | c | 1, "to b, c and stdout");
    $fdisplay(a | b | 1, "call %0d", take());
    $fdisplay(c, "to c");
    $fflush();
    $display("calls: %0d", calls);
    $fclose(a);
    $fclose(b);
    $fclose(c);
    show("a", "file_output_and_string_formatting_mcd_or_a.txt");
    show("b", "file_output_and_string_formatting_mcd_or_b.txt");
    show("c", "file_output_and_string_formatting_mcd_or_c.txt");
  end
endmodule
