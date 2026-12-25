// With a descriptor only, $fdisplay writes a newline and $fwrite writes nothing.
module file_no_arguments;
  integer f;

  task show(string name);
    integer r, ch;
    r = $fopen(name, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    f = $fopen("file_output_and_string_formatting_file_no_arguments.txt", "w");
    $fwrite(f, "a");
    $fdisplay(f);
    $fwrite(f, "b");
    $fwrite(f);
    $fwrite(f, "c");
    $fclose(f);
    show("file_output_and_string_formatting_file_no_arguments.txt");
  end
endmodule
